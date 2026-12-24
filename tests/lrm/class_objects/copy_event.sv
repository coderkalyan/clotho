// 8.12, 15.5.5: a copied event property refers to the same event; a constructed
// object has an event of its own (Table 6-7).
class C;
  event ev;
endclass

module top;
  C a, b, c;
  initial begin
    a = new;
    b = new a;
    c = new;
    $display("copy %0d, constructed %0d", a.ev == b.ev, a.ev == c.ev);
  end
endmodule
