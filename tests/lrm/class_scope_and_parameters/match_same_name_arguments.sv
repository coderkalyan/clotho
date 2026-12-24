// 8.25 a), 6.22.1 d): classes of one simple name in different scopes are different type
// arguments. Every line but the last shows a first hit.
package q1;
  class D;
  endclass
endpackage

package q2;
  class D;
  endclass
endpackage

class A;
  class N;
  endclass
endclass

class B;
  class N;
  endclass
endclass

class G #(int V = 0);
  class In;
    int w = V;
  endclass
endclass

class S #(type T = int);
  static int hits = 0;
  static function int hit();
    hits++;
    return hits;
  endfunction
endclass

module t;
  initial begin
    $display("q1::D %0d", S#(q1::D)::hit());
    $display("q2::D %0d", S#(q2::D)::hit());
    $display("A::N %0d", S#(A::N)::hit());
    $display("B::N %0d", S#(B::N)::hit());
    $display("G#(1)::In %0d", S#(G#(1)::In)::hit());
    $display("G#(2)::In %0d", S#(G#(2)::In)::hit());
    $display("q1::D again %0d", S#(q1::D)::hit());
  end
endmodule
