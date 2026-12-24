// 8.24, 8.20: an out-of-block virtual method is dispatched like any other, also when the
// object inherits it, and also from a specialization.
virtual class Abs;
  extern virtual function int tag();
  extern virtual task show();
  pure virtual function int pv();
endclass

function int Abs::tag();
  return 1;
endfunction

task Abs::show();
  #1;
  $display("abs show");
endtask

class Mid #(int K = 2) extends Abs;
  extern virtual function int tag();
  virtual function int pv();
    return 7;
  endfunction
endclass

function int Mid::tag();
  return K;
endfunction

class Leaf extends Mid#();
  virtual task show();
    $display("leaf show");
  endtask
endclass

module t;
  Mid#() m2 = new;
  Mid#(5) m5 = new;
  Leaf leaf = new;
  Abs h;
  initial begin
    h = m2;
    $display("Mid#() %0d %0d", h.tag(), h.pv());
    h.show();
    h = m5;
    $display("Mid#(5) %0d %0d", h.tag(), h.pv());
    h.show();
    h = leaf;
    $display("Leaf %0d %0d", h.tag(), h.pv());
    h.show();
  end
endmodule
