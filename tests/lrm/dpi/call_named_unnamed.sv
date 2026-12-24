// 35.6: arguments can be bound by name only if all formal arguments are named.
module t;
  import "DPI-C" function void imp_a(input int, input int b);
  initial imp_a(1, .b(2));
endmodule
