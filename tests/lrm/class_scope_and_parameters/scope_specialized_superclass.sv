// 8.23, 8.25.1: a derived class reaches the hidden members of a specialized base class
// through the explicit specialization, also one that depends on its own parameters.
class B #(int p = 1);
  int v = p;
endclass

class D #(int q = 1) extends B #(q + 1);
  int v = 50;
  function void show(string who);
    $display("%s %0d %0d %0d", who, B#(q + 1)::v, B#(q + 1)::p, v);
  endfunction
endclass

module t;
  D #(4) a = new;
  D #() b = new;
  initial begin
    a.show("D#(4)");
    b.show("D#()");
  end
endmodule
