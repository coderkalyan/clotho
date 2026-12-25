// 7.12.5, 11.4.5: a mapped comparison of 4-state operands keeps an x result.
module top;
  logic [3:0] a[] = '{4'b0011, 4'bxx11, 4'b0100};
  logic r[];
  initial begin
    r = a.map() with (item == 4'b0011);
    $display("%b %b %b", r[0], r[1], r[2]);
  end
endmodule
