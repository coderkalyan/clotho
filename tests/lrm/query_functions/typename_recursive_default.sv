// 20.6.1: $typename of a type that leads back to the class whose parameters give its
// name returns a string, and types that are not equivalent have different strings.
interface ifc #(type T = enum {A, B});
  T v;
endinterface

class Enum #(type T = enum {C, D}, int N = 0);
  static function string name();
    return $typename(T);
  endfunction
  class Inner;
  endclass
endclass

class Two #(type T = struct {int a;}, type U = struct {int a;});
  static function bit differ();
    return $typename(T) != $typename(U);
  endfunction
endclass

class Unused #(type U = struct {int a;}, type T = int);
  static function string name();
    return $typename(T);
  endfunction
endclass

typedef class Odd;
class Even #(type T = struct {Odd#() o;});
  static function string name();
    return $typename(T);
  endfunction
endclass
class Odd #(type T = struct {Even#() e;});
  static function string name();
    return $typename(T);
  endfunction
endclass

class Holder #(type V = virtual ifc);
  static function string name();
    return $typename(V);
  endfunction
endclass

module top;
  localparam string at_elaboration = $typename(Enum#());

  ifc u();
  Enum h;
  Enum #(.T(enum {C, D})) other;
  virtual ifc v1;
  virtual ifc v2;
  string s;

  initial begin
    $display("handle %b", $typename(h) == $typename(Enum#()));
    $display("elaboration %b", at_elaboration == $typename(h));
    $display("specializations differ %b", $typename(h) != $typename(Enum#(.N(1))));
    $display("other argument differs %b", $typename(h) != $typename(other));
    s = Enum#()::name();
    $display("enumerators %s", s.substr(0, 22));
    $display("two defaults differ %b", Two#()::differ());
    $display("nested classes differ %b",
             $typename(Enum#()::Inner) != $typename(Enum#(.N(1))::Inner));
    $display("unrelated argument %s", Unused#()::name());
    $display("mutual differ %b", Even#()::name() != Odd#()::name());
    s = Even#()::name();
    $display("mutual %s", s.substr(0, 6));
    $display("interface arguments differ %b",
             Holder#()::name() != Holder#(virtual ifc#(int))::name());
    $display("same virtual interface %b", $typename(v1) == $typename(v2));
  end
endmodule
