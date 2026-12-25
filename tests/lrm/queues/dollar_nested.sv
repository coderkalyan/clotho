// 6.20.7, 7.10: $ belongs to the queue whose select it is written in, so inside
// the index of an inner queue it is that queue's last index.
module top;
  int idx[$] = {2, 0};
  int q[$] = {10, 20, 30, 40};

  initial $display("inner %0d", q[idx[$]]);
endmodule
