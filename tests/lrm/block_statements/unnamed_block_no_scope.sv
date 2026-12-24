// An unnamed block without declarations adds no level to the hierarchy, so a
// named block inside it belongs to the scope around it.
module m;
  initial begin
    begin
      begin : inner
        int y;
        y = 3;
      end
    end
  end
  initial #1 $display("%0d %0d", inner.y, m.inner.y);
endmodule
