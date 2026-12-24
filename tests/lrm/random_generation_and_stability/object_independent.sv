// 18.14.3: the randomize() calls of one object do not affect those of another.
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
  seq_t alone_1, alone_2, s1, s2;

  initial begin
    o1 = new;
    o2 = new;
    o1.srandom(11);
    alone_1 = o1.draw();
    o2.srandom(22);
    alone_2 = o2.draw();
    o1.srandom(11);
    o2.srandom(22);
    for (int i = 0; i < 4; i++) begin
      void'(o1.randomize());
      s1[i] = o1.x;
      void'(o2.randomize());
      s2[i] = o2.x;
    end
    $display("first object: %b", s1 == alone_1);
    $display("second object: %b", s2 == alone_2);
  end
endmodule
