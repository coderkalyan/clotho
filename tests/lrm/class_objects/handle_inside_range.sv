// 11.4.13: a range needs a type with relational operators, which handles do not
// have.
class C;
  int x;
endclass

module top;
  C p, q;
  bit found;
  initial begin
    found = p inside {[p:q]};
  end
endmodule
