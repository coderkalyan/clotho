// 6.14, 11.4.11, by a ruling: a chandle can be the condition of ?:, and null is false.
module t;
  chandle ch;
  initial $display("null chandle: %0d", ch ? 1 : 2);
endmodule
