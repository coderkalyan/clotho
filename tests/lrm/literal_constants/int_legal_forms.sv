// 5.7.1: the legal counterpart of the use in each int_illegal_* and
// unbased_illegal_* design.
module t;
  logic [7:0] v;
  initial begin
    v = 1'd1;
    $display("%h", v);
    v = 8 'd6;
    $display("%h", v);
    v = -8'd6;
    $display("%h", v);
    v = 8'h4a;
    $display("%h", v);
    v = 8'hf_f;
    $display("%h", v);
    v = 8'o17;
    $display("%h", v);
    v = 8'd1;
    $display("%h", v);
    v = 8'dx;
    $display("%h", v);
    v = '1;
    $display("%h", v);
  end
endmodule
