// 16.8 by 16.12, F.4.1.1: a default actual is used when the instance gives no
// actual, also for a place left empty, and is overridden otherwise.
module top;
  bit clk;
  logic [3:0] v;
  int t;
  bit [0:3] fail_none, fail_given, fail_position, fail_name;

  bit [0:3][3:0] vs = 16'h1593;

  property between(val, lo = 2, hi = 8);
    lo < val && val < hi;
  endproperty

  a1: assert property (@(posedge clk) between(v))
    else fail_none[t] = 1;
  a2: assert property (@(posedge clk) between(v, 4))
    else fail_given[t] = 1;
  a3: assert property (@(posedge clk) between(v, , 10))
    else fail_position[t] = 1;
  a4: assert property (@(posedge clk) between(.val(v), .hi(10), .lo()))
    else fail_name[t] = 1;

  initial begin
    for (t = 0; t < 4; t++) begin
      v = vs[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("both defaults     fail %b", fail_none);
    $display("lo given          fail %b", fail_given);
    $display("empty by position fail %b", fail_position);
    $display("empty by name     fail %b", fail_name);
  end
endmodule
