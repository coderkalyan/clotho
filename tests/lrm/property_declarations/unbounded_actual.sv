// 16.12: $ may be the default actual or an actual, and may be passed on by a
// formal to another instance; it leaves the range without an upper bound.
module top;
  bit clk;
  logic a, b, ok;
  int t;
  bit [0:5] fail_default, fail_actual, fail_passed_on;

  bit [0:5] as  = 6'b100000;
  bit [0:5] bs  = 6'b001001;
  bit [0:5] oks = 6'b001000;

  property follows(x, y, lo, hi = $);
    x ##[lo:hi] y |-> ok;
  endproperty

  property follows_from_1(x, y, last);
    follows(x, y, 1, last);
  endproperty

  a1: assert property (@(posedge clk) follows(a, b, 1))
    else fail_default[t] = 1;
  a2: assert property (@(posedge clk) follows(a, b, 1, $))
    else fail_actual[t] = 1;
  a3: assert property (@(posedge clk) follows_from_1(a, b, $))
    else fail_passed_on[t] = 1;

  initial begin
    for (t = 0; t < 6; t++) begin
      a = as[t];
      b = bs[t];
      ok = oks[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("default   fail %b", fail_default);
    $display("actual    fail %b", fail_actual);
    $display("passed on fail %b", fail_passed_on);
  end
endmodule
