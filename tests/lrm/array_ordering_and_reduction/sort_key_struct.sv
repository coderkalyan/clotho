// 7.12.2: the relational operators shall be defined for the type of the with expression.
module top;
  typedef struct {
    byte red;
    logic [7:0] data;
  } pixel_t;
  pixel_t q[$] = '{'{5, 8'b0000x001}, '{-2, 8'bzz000010}, '{3, 8'b00000011}};
  initial begin
    q.sort with (item);
    foreach (q[i]) $display("red %0d data %b", q[i].red, q[i].data);
  end
endmodule
