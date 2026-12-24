// Every change to 1 is a rise and every change to 0 a fall, also from x and z; x and z
// are values that can be left, entered and kept. No result is x.
module top;
  bit clk;
  logic v;
  logic is_rose, is_fell, is_stable, is_changed;
  int n = 1;
  logic [1:9] v_table       = 9'b01x1z0xzz;  // v at each tick, after the default x
  logic [1:9] rose_table    = 9'b010100000;
  logic [1:9] fell_table    = 9'b100001000;
  logic [1:9] stable_table  = 9'b000000001;
  logic [1:9] changed_table = 9'b111111110;
  bit [1:9] rose_ok, fell_ok, stable_ok, changed_ok;

  cover property (@(posedge clk) $rose(v) === is_rose) rose_ok[n] = 1;
  cover property (@(posedge clk) $fell(v) === is_fell) fell_ok[n] = 1;
  cover property (@(posedge clk) $stable(v) === is_stable) stable_ok[n] = 1;
  cover property (@(posedge clk) $changed(v) === is_changed) changed_ok[n] = 1;

  initial begin
    repeat (9) begin
      v = v_table[n];
      is_rose = rose_table[n];
      is_fell = fell_table[n];
      is_stable = stable_table[n];
      is_changed = changed_table[n];
      #5 clk = 1;
      #5 clk = 0;
      n = n + 1;
    end
    $display("$rose: holds at ticks %b", rose_ok);
    $display("$fell: holds at ticks %b", fell_ok);
    $display("$stable: holds at ticks %b", stable_ok);
    $display("$changed: holds at ticks %b", changed_ok);
  end
endmodule
