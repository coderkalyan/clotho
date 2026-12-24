// 3.13: packages, modules and compilation-unit items are named in three separate name spaces.
package one;
  int x = 1;
endpackage

module one;
  initial $display("module one");
endmodule

int two = 2;

module two;
  initial #1 $display("module two");
endmodule

module top;
  import one::x;
  one u1();
  two u2();
  initial #2 $display("package one %0d, variable two %0d", x, two);
endmodule
