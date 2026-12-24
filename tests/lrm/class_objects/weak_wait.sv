// 8.30.3: a wait on get() is resumed when the weak reference is cleared.
class C;
  int x;
endclass

module top;
  C c;
  weak_reference #(C) w;
  initial begin
    c = new;
    w = new(c);
    fork
      begin
        wait (w.get() == null);
        $display("cleared at %0d", $time);
      end
      #5 w.clear();
    join
    $display("object still there %0d", c != null);
  end
endmodule
