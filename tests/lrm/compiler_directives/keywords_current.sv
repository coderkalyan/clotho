// "1800-2012", "1800-2017" and "1800-2023" reserve the words of Table 22-6, such as
// soft (22.14.8, 22.14.9).
`begin_keywords "1800-2012"
module a;
  class C; rand int x; constraint c { soft x == 12; } endclass
  C o = new;
  initial begin void'(o.randomize()); #1 $display("1800-2012 %0d", o.x); end
endmodule
`end_keywords
`begin_keywords "1800-2017"
module b;
  class C; rand int x; constraint c { soft x == 17; } endclass
  C o = new;
  initial begin void'(o.randomize()); #2 $display("1800-2017 %0d", o.x); end
endmodule
`end_keywords
`begin_keywords "1800-2023"
module c;
  class C; rand int x; constraint c { soft x == 23; } endclass
  C o = new;
  initial begin void'(o.randomize()); #3 $display("1800-2023 %0d", o.x); end
endmodule
`end_keywords
