// 18.4.2: a static randc variable has one sequence, shared by every instance of
// the class that declares it, including instances of derived classes.
class Base;
  static randc bit [3:0] c;
endclass

class Derived extends Base;
endclass

module top;
  Base b = new;
  Derived d = new;
  bit [15:0] seen;
  int ok;

  initial begin
    for (int pass = 0; pass < 2; pass++) begin
      ok = 0;
      seen = 0;
      repeat (8) begin
        ok += b.randomize();
        seen[Base::c] = 1;
        ok += d.randomize();
        seen[Base::c] = 1;
      end
      $display("pass %0d: ok=%0d seen=%h", pass, ok, seen);
    end
  end
endmodule
