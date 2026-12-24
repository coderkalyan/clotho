// 8.30.2, 8.30.5: a weak reference may be created from null, without a warning,
// and the identification value of null is 0.
class C;
  int x;
endclass

module top;
  C none;
  weak_reference #(C) w;
  initial begin
    w = new(null);
    $display("reference %0d, referent is null %0d", w != null, w.get() == null);
    $display("id %0d %0d", weak_reference#(C)::get_id(null), weak_reference#(C)::get_id(none));
  end
endmodule
