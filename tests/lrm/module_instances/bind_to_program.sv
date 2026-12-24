// 23.11: the target of a bind shall be a module or an interface, not a program.
package p;
  checker chk(logic [7:0] d);
  endchecker
endpackage

program prog;
  logic [7:0] v = 8'h11;
endprogram

module top;
  prog a();
  bind prog p::chk c(v);
endmodule
