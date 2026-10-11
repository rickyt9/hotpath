# Order Book + Matching Engine

Price levels: how do you store each side’s price levels so you can find the best quickly, and find or insert any level?
Orders within a level: what holds the orders at one price, given you need FIFO for matching but also removal from the middle for cancels?
Cancel by ID: how do you get from an order_id to the order quickly?
Memory: where do order objects live, and what happens on cancel or full fill?

What you need to be clear on before answering the four questions:

Bid / ask: buyers’ and sellers’ resting orders, and the best of each
Limit order: “buy up to 10 at price ≤ 100” — fills against anything at that price or better, rests if not fully filled
Price-time priority: best price fills first; at the same price, earliest order first
Partial fills: one incoming order can fill against several resting ones, and a resting order can be partially consumed
Cancels: remove a resting order by ID
