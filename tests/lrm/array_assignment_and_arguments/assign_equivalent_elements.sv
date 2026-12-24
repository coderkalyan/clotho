module top;
  typedef struct packed {
    bit [3:0] hi;
    bit [3:0] lo;
  } halves_t;
  bit [7:0] a [2];
  bit [1:2][4:1] m [2];
  halves_t s [2];
  int i [2];
  bit signed [0:31] w [2];
  initial begin
    a = '{8'h12, 8'h34};
    m = a;
    s = a;
    $display("packed array: %h %h %h", m[0][1], m[0][2], m[1]);
    $display("packed struct: %h %h", s[1].hi, s[1].lo);
    w = '{-5, 6};
    i = w;
    $display("int: %0d %0d", i[0], i[1]);
    $finish;
  end
endmodule
