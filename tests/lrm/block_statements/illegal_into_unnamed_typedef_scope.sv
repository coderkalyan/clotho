module m;
  initial begin
    typedef int num_t;
    begin : inner
      int y;
      y = 3;
    end
  end
  initial #1 $display("%0d", m.inner.y);
endmodule
