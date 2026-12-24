// 6.20.3: a type parameter may not be the class scope prefix of a type in a variable declaration.
class X;
  typedef byte T;
endclass
module top #(type C = X);
  C::T x;
endmodule
