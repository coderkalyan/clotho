// 8.16, 8.26.5, 8.25: classes and interface classes of one name in two packages are different
// types, and so are specializations with them as arguments.
package p0;
  class Root; endclass
endpackage
package q1;
  interface class Tag; endclass
  class Packet extends p0::Root implements Tag; endclass
endpackage
package q2;
  interface class Tag; endclass
  class Packet extends p0::Root implements Tag; endclass
endpackage

class Box #(type T = int) extends p0::Root; endclass

module top;
  p0::Root r;
  q1::Packet a1;
  q2::Packet a2;
  q1::Tag i1;
  q2::Tag i2;
  Box#(q1::Packet) b1;
  Box#(q2::Packet) b2;
  int other, same;
  initial begin
    a1 = new;
    r = a1;
    other = $cast(a2, r);
    same = $cast(a1, r);
    $display("class %0d %0d", other, same);
    other = $cast(i2, r);
    same = $cast(i1, r);
    $display("interface %0d %0d", other, same);
    b1 = new;
    r = b1;
    other = $cast(b2, r);
    same = $cast(b1, r);
    $display("argument %0d %0d", other, same);
  end
endmodule
