// 11.5.1: a write to a part-select wholly out of range or with an unknown base
// leaves the stored value alone.
module t;
  logic [7:0] v = 8'h5A;
  integer     i;
  initial begin
    i = 8;
    v[i +: 4] = 4'hF;
    $display("above %h", v);
    i = 'x;
    v[i +: 4] = 4'hF;
    $display("unknown %h", v);
  end
endmodule
