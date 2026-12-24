// 7.10.2: the item argument has the element type, so the actual is converted to it
// before it is stored.
module top;
  byte bq[$];
  bit [3:0] nq[$];
  int iq[$];
  real rq[$];

  initial begin
    bq.push_back(200);
    bq.insert(0, 300);
    $display("byte %0d %0d", bq[0], bq[1]);
    nq.push_front(8'hA5);
    $display("4 bits %0d", nq[0]);
    iq.push_back(2.5);
    iq.push_back(8'b0000_1x01);
    $display("int %0d %0d", iq[0], iq[1]);
    rq.push_back(7);
    $display("real %0.2f", rq[0] / 2);
  end
endmodule
