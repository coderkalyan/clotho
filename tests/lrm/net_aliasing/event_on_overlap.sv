// A change made through one name is an event on every name that holds the
// bit, and on no name that does not. Each step changes one bit.
module top;
  wire [7:0] bus;
  wire [3:0] lo;
  logic [3:0] dl = 4'b0000, dh = 4'b0000;
  int on_bus, on_high, on_lo;
  assign lo = dl;
  assign bus[7:4] = dh;
  alias bus[3:0] = lo;

  always @(bus) on_bus++;
  always @(bus[7:4]) on_high++;
  always @(lo) on_lo++;

  initial begin
    #1 on_bus = 0; on_high = 0; on_lo = 0;
    #1 dl = 4'b0001;
    #1 $display("lo changed: bus=%0d bus[7:4]=%0d lo=%0d", on_bus, on_high, on_lo);
    dh = 4'b0001;
    #1 $display("bus[7:4] changed: bus=%0d bus[7:4]=%0d lo=%0d", on_bus, on_high, on_lo);
    $finish;
  end
endmodule
