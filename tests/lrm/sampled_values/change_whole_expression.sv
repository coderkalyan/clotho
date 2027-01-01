// 16.9.3, 16.5.1: a value change function compares two values of the whole
// operand, each computed from the sampled values of all its variables
// (including an index) at the respective tick.
interface bus_if;
  bit a = 0;
endinterface

module leaf;
  bit b = 0;
endmodule

module change_whole_expression;
  bit clk = 0;
  bus_if bus();
  leaf u();
  logic [3:0][3:0] m = 16'h7337;
  bit [1:0] i = 0;
  bit [1:0] n = 0;

  bit or_rose, or_fell, xor_changed, elem_changed, eq_rose;

  // n changes in the same time step as the clock, so its sampled value at
  // tick k is k-1 (modulo 4).
  always @(posedge clk) n <= n + 2'd1;

  cover property (@(posedge clk) $rose(bus.a || u.b))   or_rose = 1;
  cover property (@(posedge clk) $fell(bus.a || u.b))   or_fell = 1;
  cover property (@(posedge clk) $changed(bus.a ^ u.b)) xor_changed = 1;
  cover property (@(posedge clk) $changed(m[i]))        elem_changed = 1;
  cover property (@(posedge clk) $rose(n == 2'd2))      eq_rose = 1;

  task tick(input int k);
    #5 clk = 1;
    #5 $display("tick %0d: rose(a||b)=%b fell(a||b)=%b changed(a^b)=%b changed(m[i])=%b rose(n==2)=%b",
                k, or_rose, or_fell, xor_changed, elem_changed, eq_rose);
    {or_rose, or_fell, xor_changed, elem_changed, eq_rose} = '0;
    clk = 0;
  endtask

  initial begin
    tick(1);
    bus.a = 1;            i = 3;  // m[i] stays 7
    tick(2);
    bus.a = 0; u.b = 1;   i = 2;  // m[i] goes from 7 to 3
    tick(3);
    bus.a = 1; u.b = 0;   i = 1;  // m[i] stays 3
    tick(4);
    bus.a = 0;            m[0] = 4'h0;  // not the selected element
    tick(5);
  end
endmodule
