// 35.4, 35.5.4: legal combinations of names and signatures. Nothing is called; a wrong
// refusal is reported on the line of the pair it concerns.
import "DPI-C" function int two_scopes(int a, int b = 1);

package p;
  import "DPI-C" calc_int = function int calc(int a);
endpackage

module leaf #(parameter int W = 8);
  // Two instances with the same width.
  import "DPI-C" function void per_instance(input bit [W-1:0] x);
endmodule

module t;
  typedef int word_t;
  typedef enum int {LOW, HIGH} level_t;

  // The same subroutine in two scopes; argument names and defaults differ.
  import "DPI-C" function int two_scopes(int x = 2, int y);

  // The same SystemVerilog name as in p, but another c_identifier and signature.
  import "DPI-C" calc_real = function real calc(real a, real b);

  // Two SystemVerilog names in one scope for one foreign function.
  import "DPI-C" function int open_queue(input string name);
  import "DPI-C" open_queue = function int open_default(input string s = "anon");

  // Inherited direction and type (13.4).
  import "DPI-C" mix = function void mix_a(int x, y, output byte u, v);
  import "DPI-C" mix = function void mix_b(input int x, input int y, output byte u, output byte v);

  // A typedef and the type it renames (6.22.1).
  import "DPI-C" scale = function word_t scale_a(word_t x, output word_t y);
  import "DPI-C" scale = function int scale_b(int x, output int y);

  // An enumeration and its base type (35.5.6).
  import "DPI-C" level = function void level_a(input level_t x);
  import "DPI-C" level = function void level_b(input int x);

  // Dimensions without a formal name are packed.
  import "DPI-C" grid = function void grid_a(input bit [7:0][3:0]);
  import "DPI-C" grid = function void grid_b(input bit [7:0][3:0] x);

  // [4] means [0:3] (7.4.2).
  import "DPI-C" list = function void list_a(input int x [4]);
  import "DPI-C" list = function void list_b(input int x [0:3]);

  leaf #(8) u0();
  leaf #(8) u1();
  initial $display("all signatures agree");
endmodule
