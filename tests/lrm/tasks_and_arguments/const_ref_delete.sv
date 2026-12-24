module top;
  int h[int];
  task automatic change(const ref int r[int]);
    r.delete(5);
  endtask
  initial change(h);
endmodule
