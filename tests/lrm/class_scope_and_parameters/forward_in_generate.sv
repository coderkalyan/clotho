// 6.18, 8.27: a forward declaration in a generate block is resolved in that block.
module t;
  for (genvar i = 1; i < 3; i++) begin : g
    typedef class X;

    class H;
      X x;
      function new();
        x = new;
      endfunction
    endclass

    class X;
      int id = i * 10;
    endclass

    H h = new;
    initial #i $display("%0d", h.x.id);
  end
endmodule
