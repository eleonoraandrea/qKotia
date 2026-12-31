// Copyright (c) 2024-present The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or https://www.opensource.org/licenses/mit-license.php.

#include <chainparams.h>
#include <node/miner.h>
#include <net_processing.h>
#include <pow.h>
#include <test/util/setup_common.h>
#include <validation.h>

#include <boost/test/unit_test.hpp>

BOOST_FIXTURE_TEST_SUITE(peerman_tests, RegTestingSetup)

/** Window, in blocks, for connecting to NODE_NETWORK_LIMITED peers */
static constexpr int64_t NODE_NETWORK_LIMITED_ALLOW_CONN_BLOCKS = 720;

static void mineBlock(const node::NodeContext& node, std::chrono::seconds block_time)
{
    auto curr_time = GetTime<std::chrono::seconds>();
    SetMockTime(block_time); // update time so the block is created with it
    node::BlockAssembler::Options options;
    CBlock block = node::BlockAssembler{node.chainman->ActiveChainstate(), nullptr, options}.CreateNewBlock(CScript() << OP_TRUE)->block;
    while (!CheckProofOfWork(block.GetPoWHash(), block.nBits, node.chainman->GetConsensus())) ++block.nNonce;
    block.fChecked = true; // little speedup
    SetMockTime(curr_time); // process block at current time
    Assert(node.chainman->ProcessNewBlock(std::make_shared<const CBlock>(block), /*force_processing=*/true, /*min_pow_checked=*/true, nullptr));
    node.validation_signals->SyncWithValidationInterfaceQueue(); // drain events queue
}

// Verifying when network-limited peer connections are desirable based on the node's proximity to the tip
BOOST_AUTO_TEST_CASE(connections_desirable_service_flags)
{
    std::unique_ptr<PeerManager> peerman = PeerManager::make(*m_node.connman, *m_node.addrman, nullptr, *m_node.chainman, *m_node.mempool, *m_node.warnings, {});
    auto consensus = m_node.chainman->GetParams().GetConsensus();

    // SegWit is in force from the beginning here
    const ServiceFlags witness{NODE_WITNESS};

    // Check we start connecting to full nodes
    ServiceFlags peer_flags{NODE_WITNESS | NODE_NETWORK_LIMITED};
    BOOST_CHECK(peerman->GetDesirableServiceFlags(peer_flags) == ServiceFlags(NODE_NETWORK | witness));

    // Make peerman aware of the initial best block and verify we accept limited peers when we start close to the tip time.
    auto tip = WITH_LOCK(::cs_main, return m_node.chainman->ActiveChain().Tip());
    uint64_t tip_block_time = tip->GetBlockTime();
    int tip_block_height = tip->nHeight;
    peerman->SetBestBlock(tip_block_height, std::chrono::seconds{tip_block_time});

    SetMockTime(tip_block_time + 1); // Set node time to tip time
    BOOST_CHECK(peerman->GetDesirableServiceFlags(peer_flags) == ServiceFlags(NODE_NETWORK_LIMITED | witness));

    // Check we don't disallow limited peers connections when we are behind but still recoverable (below the connection safety window)
    SetMockTime(GetTime<std::chrono::seconds>() + std::chrono::seconds{consensus.nTargetSpacing * (NODE_NETWORK_LIMITED_ALLOW_CONN_BLOCKS - 1)});
    BOOST_CHECK(peerman->GetDesirableServiceFlags(peer_flags) == ServiceFlags(NODE_NETWORK_LIMITED | witness));

    // Check we disallow limited peers connections when we are further than the limited peers safety window
    SetMockTime(GetTime<std::chrono::seconds>() + std::chrono::seconds{consensus.nTargetSpacing * 2});
    BOOST_CHECK(peerman->GetDesirableServiceFlags(peer_flags) == ServiceFlags(NODE_NETWORK | witness));

    // By now, we tested that the connections desirable services flags change based on the node's time proximity to the tip.
    // Now, perform the same tests for when the node receives a block.
    m_node.validation_signals->RegisterValidationInterface(peerman.get());

    // First, verify a block in the past doesn't enable limited peers connections
    // At this point, our time is (NODE_NETWORK_LIMITED_ALLOW_CONN_BLOCKS + 1) * 2 minutes ahead the tip's time.
    mineBlock(m_node, /*block_time=*/std::chrono::seconds{tip_block_time + 1});
    BOOST_CHECK(peerman->GetDesirableServiceFlags(peer_flags) == ServiceFlags(NODE_NETWORK | witness));

    // Verify a block close to the tip enables limited peers connections
    mineBlock(m_node, /*block_time=*/GetTime<std::chrono::seconds>());
    BOOST_CHECK(peerman->GetDesirableServiceFlags(peer_flags) == ServiceFlags(NODE_NETWORK_LIMITED | witness));

    // Lastly, verify the stale tip checks can disallow limited peers connections after not receiving blocks for a prolonged period.
    SetMockTime(GetTime<std::chrono::seconds>() + std::chrono::seconds{consensus.nTargetSpacing * NODE_NETWORK_LIMITED_ALLOW_CONN_BLOCKS + 1});
    BOOST_CHECK(peerman->GetDesirableServiceFlags(peer_flags) == ServiceFlags(NODE_NETWORK | witness));
}

struct NewAddressesTestingSetup : public TestingSetup {
    NewAddressesTestingSetup() : TestingSetup{ChainType::REGTEST, {.extra_args = {"-vbparams=newaddresses:0:9223372036854775807"}}} {}
};

// The blocks of nodes without NODE_WITNESS are complete until SegWit starts
BOOST_FIXTURE_TEST_CASE(connections_to_old_nodes, NewAddressesTestingSetup)
{
    std::unique_ptr<PeerManager> peerman = PeerManager::make(*m_node.connman, *m_node.addrman, nullptr, *m_node.chainman, *m_node.mempool, *m_node.warnings, {});
    ChainstateManager& chainman{*m_node.chainman};
    int64_t time{WITH_LOCK(::cs_main, return chainman.ActiveChain().Tip()->GetBlockTime())};
    for (int height = 1; height <= 432; ++height) {
        time += 60;
        // The clock goes with the chain. A node that is far behind does not count.
        SetMockTime(time);
        mineBlock(m_node, std::chrono::seconds{time});
        BOOST_REQUIRE_EQUAL(WITH_LOCK(::cs_main, return chainman.ActiveChain().Height()), height);
        // Counting begins after the first 144 blocks, the second 144 blocks are all for the start, and it comes after the third
        const bool certain{height >= 287};
        BOOST_CHECK(peerman->GetDesirableServiceFlags(NODE_NETWORK) == (certain ? ServiceFlags(NODE_NETWORK | NODE_WITNESS) : NODE_NETWORK));
        for (const auto dep : {Consensus::DEPLOYMENT_SEGWIT, Consensus::DEPLOYMENT_TAPROOT}) {
            BOOST_CHECK_EQUAL(chainman.ActivationHeight(dep).value_or(-1), certain ? 432 : -1);
            BOOST_CHECK_EQUAL(WITH_LOCK(::cs_main, return DeploymentActiveAfter(chainman.ActiveChain().Tip(), chainman, dep)), height >= 431);
        }
        BOOST_CHECK_EQUAL(chainman.NewAddressesCount().value_or(-1), height < 143 || certain ? -1 : height - 143);
    }
    BOOST_CHECK(!chainman.ActivationHeight(Consensus::DEPLOYMENT_CSV));
    BOOST_CHECK_EQUAL(chainman.ActivationHeight(Consensus::DEPLOYMENT_PQ).value_or(-1), 0);

    // When the blocks that decided are gone, it is open again
    CBlockIndex* last{WITH_LOCK(::cs_main, return chainman.ActiveChain()[287])};
    BlockValidationState state;
    BOOST_REQUIRE(chainman.ActiveChainstate().InvalidateBlock(state, last));
    BOOST_CHECK(!chainman.ActivationHeight(Consensus::DEPLOYMENT_SEGWIT));
    BOOST_CHECK_EQUAL(chainman.NewAddressesCount().value_or(-1), 143);
    BOOST_CHECK(peerman->GetDesirableServiceFlags(NODE_NETWORK) == NODE_NETWORK);
}

BOOST_AUTO_TEST_SUITE_END()
