// 18.13.3, 18.15: srandom seeds an object at any time; the seed alone
// determines what randomize() then produces, in this object or another.
module top;
  typedef bit [3:0][31:0] seq_t;

  class R;
    rand int x;
    function seq_t draw();
      seq_t s;
      for (int i = 0; i < 4; i++) begin
        void'(this.randomize());
        s[i] = x;
      end
      return s;
    endfunction
  endclass

  R     o1, o2;
  seq_t a, b, c;

  initial begin
    o1 = new;
    o2 = new;
    o1.srandom(300);
    a = o1.draw();
    o1.srandom(300);
    b = o1.draw();
    o2.srandom(300);
    c = o2.draw();
    $display("same object: %b", a == b);
    $display("another object: %b", a == c);
  end
endmodule
