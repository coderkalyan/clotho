// 11.4.11: null can be either arm beside a class handle, or both arms.
module t;
  class C;
  endclass
  logic one = 1'b1, zero = 1'b0;
  C c, r;
  initial begin
    c = new;
    r = one ? c : null;
    $display("1 c null: null %b, c %b", r == null, r == c);
    r = zero ? c : null;
    $display("0 c null: null %b, c %b", r == null, r == c);
    r = zero ? null : c;
    $display("0 null c: null %b, c %b", r == null, r == c);
    r = one ? null : null;
    $display("1 null null: null %b, c %b", r == null, r == c);
  end
endmodule
