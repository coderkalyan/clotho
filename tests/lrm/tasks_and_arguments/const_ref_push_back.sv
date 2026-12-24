module top;
  int q[$];
  task automatic change(const ref int r[$]);
    r.push_back(4);
  endtask
  initial change(q);
endmodule
