// 8.25: a specialization written with the parameters of the class around it is the one
// their values give, and matches the same specialization written out elsewhere.
class D1;
endclass
class D2;
endclass

class Reg #(type T = int, string S = "");
  static int hits = 0;
  static function int hit();
    hits++;
    return hits;
  endfunction
endclass

class Comp #(type T = int, string S = "?");
  typedef Comp#(T, S) this_type;
  static function int enroll();
    return Reg#(this_type, S)::hit();
  endfunction
endclass

module t;
  initial begin
    $display("D1 %0d", Comp#(D1)::enroll());
    $display("D2 %0d", Comp#(D2)::enroll());
    $display("D1 %0d", Comp#(D1)::enroll());
    $display("written out %0d", Reg#(Comp#(D1), "?")::hits);
  end
endmodule
