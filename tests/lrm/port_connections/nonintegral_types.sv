// 23.3.3: values of all data types pass through ports, among them unpacked
// structures and reals, and follow later changes.
typedef struct {
  int a;
  real r;
} rec_t;

module child(input var rec_t i, output rec_t o);
  assign o.a = i.a + 1;
  assign o.r = i.r * 2.0;
endmodule

module top;
  rec_t i, o;
  child c(i, o);

  initial begin
    i.a = 4;
    i.r = 1.5;
    #1 $display("%0d %0.1f", o.a, o.r);
    i.a = 7;
    #1 $display("%0d %0.1f", o.a, o.r);
  end
endmodule
