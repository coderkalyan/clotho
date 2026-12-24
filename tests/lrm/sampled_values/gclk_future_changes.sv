// What $rising_gclk, $falling_gclk, $steady_gclk and $changing_gclk return at each
// of the first nine global clock ticks. Bit k of a result belongs to tick k.
module top;
  bit g;
  int n = 1;
  logic [1:0] v = 2'b00;
  bit [1:9] rising, falling, steady, changing;

  global clocking gcb @(posedge g);
  endclocking

  for (genvar k = 1; k <= 9; k++) begin : at_tick
    cover property (@(posedge g) n == k && $rising_gclk(v)) rising[k] = 1;
    cover property (@(posedge g) n == k && $falling_gclk(v)) falling[k] = 1;
    cover property (@(posedge g) n == k && $steady_gclk(v)) steady[k] = 1;
    cover property (@(posedge g) n == k && $changing_gclk(v)) changing[k] = 1;
  end

  task tick(input logic [1:0] next_value);
    #5 g = 1;
    #5 g = 0;
    n = n + 1;
    v = next_value;
  endtask

  initial begin
    tick(2'b01);  // 1: the LSB changes to 1
    tick(2'b11);  // 2: only the MSB changes
    tick(2'b10);  // 3: the LSB changes to 0
    tick(2'b10);  // 4: nothing changes
    tick(2'b1x);  // 5: the LSB changes to x
    tick(2'b1x);  // 6: nothing changes
    tick(2'b11);  // 7: the LSB changes from x to 1
    tick(2'b1z);  // 8: the LSB changes to z
    tick(2'b10);  // 9: the LSB changes from z to 0
    #5 g = 1;
    #5;
    $display("rising=%b", rising);
    $display("falling=%b", falling);
    $display("steady=%b", steady);
    $display("changing=%b", changing);
  end
endmodule
