`timescale 1ns/1ns
// An output may be a concatenation of variables, elements and slices, or a slice of a net.
// A drive sets each part and nothing else.
module top;
  bit clk = 0;
  logic [3:0] a = 0;
  logic [3:0] mem[2] = '{0, 0};
  logic [7:0] v = 8'b1000_0001;
  wire [7:0] n;

  assign n = 8'b0zzz_zzz1;

  clocking cb @(posedge clk);
    output o = { a, mem[1], v[6:3] };
    output p = n[6:3];
  endclocking

  initial begin
    #5 $display("net before %b", n);
    #5 clk = 1;
  end

  initial begin
    @(cb);
    cb.o <= 12'h5ca;
    cb.p <= 4'b1010;
    #1;
    $display("variable %h", a);
    $display("elements %h %h", mem[0], mem[1]);
    $display("slice %b", v);
    $display("net after %b", n);
  end
endmodule
