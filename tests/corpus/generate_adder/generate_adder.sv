`timescale 1ns/1ps

// A parameterized ripple-carry adder built with a generate loop, a generate-if that
// picks a carry-select tail for wide instances, signed and unsigned uses of the sum,
// and three widths of it side by side.
module full_adder (input logic a, b, cin, output logic s, cout);
  assign {cout, s} = a + b + cin;
endmodule

module ripple #(parameter int W = 8) (
  input  logic [W-1:0] a, b,
  input  logic         cin,
  output logic [W-1:0] s,
  output logic         cout
);
  logic [W:0] c;
  assign c[0] = cin;
  for (genvar i = 0; i < W; i++) begin : bit_
    full_adder fa (.a(a[i]), .b(b[i]), .cin(c[i]), .s(s[i]), .cout(c[i+1]));
  end
  if (W > 8) begin : wide
    // A second carry chain computed with the operator, checked against the ripple.
    logic [W:0] direct;
    assign direct = a + b + cin;
  end
  assign cout = c[W];
endmodule

module tb;
  logic [3:0]  a4, b4;
  logic [7:0]  a8, b8;
  logic [15:0] a16, b16;
  logic        cin;
  logic [3:0]  s4;
  logic [7:0]  s8;
  logic [15:0] s16;
  logic        c4, c8, c16;

  // The loop variable is the module's: a for loop's own declaration lives in an implicit
  // block whose dump scope name each tool picks (Clotho unnamedblk1, Icarus $ivl_for_loop0).
  int i;

  ripple #(4)  r4  (.a(a4),  .b(b4),  .cin, .s(s4),  .cout(c4));
  ripple #(8)  r8  (.a(a8),  .b(b8),  .cin, .s(s8),  .cout(c8));
  ripple #(16) r16 (.a(a16), .b(b16), .cin, .s(s16), .cout(c16));

  initial begin
    $dumpfile("generate_adder.vcd");
    $dumpvars;
    for (i = 0; i < 24; i++) begin
      a4  = 4'(i * 7);   b4  = 4'(i * 5 + 3);
      a8  = 8'(i * 37);  b8  = 8'(255 - i * 11);
      a16 = 16'(i * 4099); b16 = 16'(65535 - i * 3001);
      cin = i[0];
      #1;
      $display("%2d: %h+%h+%b=%b_%h  %h+%h=%b_%h (%0d signed %0d)  %h+%h=%b_%h direct %h",
               i, a4, b4, cin, c4, s4, a8, b8, c8, s8, s8, $signed(s8), a16, b16, c16, s16,
               r16.wide.direct);
      #9;
    end
    a8 = 8'bx0x1_0000; b8 = 8'h01; cin = 0;
    #1 $display("x in: %b+%b = %b carry %b", a8, b8, s8, c8);
    #9 $finish;
  end
endmodule
