// 16.9.3, 16.5.1: at the first tick the operand is compared with its default
// sampled value, which is the expression evaluated with the declaration
// initializers of its variables, or the type's default where there is none.
module change_first_tick;
  parameter logic [3:0] P = 4'd9;

  bit clk = 0;
  bit z = 0;
  bit d = 1;
  logic u;
  logic [3:0] q = 4'd0;

  bit not_rose, cat_fell, isx_fell, or_changed, param_stable;

  cover property (@(posedge clk) $rose(!z))          not_rose = 1;
  cover property (@(posedge clk) $fell({2'b00, d}))  cat_fell = 1;
  cover property (@(posedge clk) $fell(u === 1'bx))  isx_fell = 1;
  cover property (@(posedge clk) $changed(u | 1'b1)) or_changed = 1;
  cover property (@(posedge clk) $stable(q + P))     param_stable = 1;

  task tick(input int n);
    #5 clk = 1;
    #5 $display("tick %0d: rose(!z)=%b fell({0,d})=%b fell(u===x)=%b changed(u|1)=%b stable(q+P)=%b",
                n, not_rose, cat_fell, isx_fell, or_changed, param_stable);
    {not_rose, cat_fell, isx_fell, or_changed, param_stable} = '0;
    clk = 0;
  endtask

  initial begin
    // Assignments at time 0 do not alter the default sampled values.
    d = 0;
    u = 0;
    tick(1);
    tick(2);
  end
endmodule
