// 8.23, 8.25: the static properties of a nested class belong to that class in that
// container, and in that specialization of the container.
class A;
  class N;
    static int x = 1;
  endclass
endclass

class B;
  class N;
    static int x = 2;
  endclass
endclass

class G #(int V = 0);
  class In;
    static int y = V;
    static function int get();
      return In::y;
    endfunction
  endclass
endclass

module t;
  initial begin
    $display("containers %0d %0d", A::N::x, B::N::x);
    $display("specializations %0d %0d", G#(1)::In::get(), G#(2)::In::get());
    G#(1)::In::y = 9;
    $display("after a write %0d %0d", G#(1)::In::get(), G#(2)::In::get());
  end
endmodule
