// 10.6.2: constant selects of a vector net can be forced. The forces are independent,
// each is ended by its own release, and the free bits follow the driver.
module top;
  localparam int I = 1;
  logic [4:1] d = 4'b0000;
  wire [4:1] w;

  assign w = d;

  initial begin
    #1 force w[I] = 1'b1;
    #1 $display("bit 1 forced: %b", w);
    force w[4:3] = 2'b11;
    #1 $display("bits 4:3 forced too: %b", w);
    d = 4'b00z0;
    #1 $display("driver changed: %b", w);
    release w[I];
    #1 $display("bit 1 released: %b", w);
    release w[4:3];
    #1 $display("bits 4:3 released: %b", w);
    force w[3:2] = 2'bx1;
    #1 $display("bits 3:2 forced: %b", w);
  end
endmodule
