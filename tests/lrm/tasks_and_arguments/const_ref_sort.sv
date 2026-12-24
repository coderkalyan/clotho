module top;
  int d[];
  task automatic change(const ref int r[]);
    r.sort();
  endtask
  initial change(d);
endmodule
