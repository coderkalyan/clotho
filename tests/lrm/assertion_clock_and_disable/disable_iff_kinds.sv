// 16.12, 16.6: any expression may be the condition; it is live, and true as in an if statement.
// Each condition changes only from 8 to 9, during the attempt from 5 to 15, and disables that one.
// A value of x is false and disables nothing.
class C;
  static bit s;
endclass
module t;
  bit clk, low;
  bit hi = 1;
  bit [127:0] wide;
  real re;
  logic [3:0] part = 0;
  logic one = 0;
  bit [1:0] sel = 2'b10;
  bit i;
  bit q[$] = '{0};
  struct { bit other; bit r; } st;
  if (1) begin : g
    bit r;
  end
  bit arg;
  function automatic bit same(bit v);
    return v;
  endfunction
  string fails[10];
  function automatic void note(int k);
    fails[k] = {fails[k], $sformatf(" %0d", $time)};
  endfunction
  a0: assert property (@(posedge clk) disable iff (wide) hi |=> low) else note(0);
  a1: assert property (@(posedge clk) disable iff (re) hi |=> low) else note(1);
  a2: assert property (@(posedge clk) disable iff (part) hi |=> low) else note(2);
  a3: assert property (@(posedge clk) disable iff (one) hi |=> low) else note(3);
  a4: assert property (@(posedge clk) disable iff (sel[i]) hi |=> low) else note(4);
  a5: assert property (@(posedge clk) disable iff (q[0]) hi |=> low) else note(5);
  a6: assert property (@(posedge clk) disable iff (st.r) hi |=> low) else note(6);
  a7: assert property (@(posedge clk) disable iff (C::s) hi |=> low) else note(7);
  a8: assert property (@(posedge clk) disable iff (g.r) hi |=> low) else note(8);
  a9: assert property (@(posedge clk) disable iff (same(arg)) hi |=> low) else note(9);
  always #5 clk = !clk;
  initial begin
    #8;
    wide[100] = 1; re = 0.25; part = 4'b1x00; one = 1'bx; i = 1;
    q[0] = 1; st.r = 1; C::s = 1; g.r = 1; arg = 1;
    #1;
    wide[100] = 0; re = 0; part = 0; one = 0; i = 0;
    q[0] = 0; st.r = 0; C::s = 0; g.r = 0; arg = 0;
    #28;
    $display("bit 100 of a vector:%s", fails[0]);
    $display("real 0.25:%s", fails[1]);
    $display("4'b1x00:%s", fails[2]);
    $display("1'bx:%s", fails[3]);
    $display("changing index:%s", fails[4]);
    $display("queue element:%s", fails[5]);
    $display("struct member:%s", fails[6]);
    $display("static class property:%s", fails[7]);
    $display("hierarchical name:%s", fails[8]);
    $display("function call:%s", fails[9]);
    $finish;
  end
endmodule
