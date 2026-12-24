// 11.2.2, 11.4.5: on unpacked arrays == gives x only if x bits leave the
// relation ambiguous, and === matches x bits.
module t;
  logic [3:0] a[2] = '{4'd1, 4'bxxxx};
  logic [3:0] same[2] = '{4'd1, 4'bxxxx};
  logic [3:0] maybe[2] = '{4'd1, 4'd0};
  logic [3:0] differs[2] = '{4'd2, 4'd0};
  logic [3:0] x_first[2] = '{4'bxxxx, 4'd1};
  logic [3:0] differs_last[2] = '{4'd0, 4'd2};
  initial begin
    $display("ambiguous: == %b != %b", a == maybe, a != maybe);
    $display("mismatch before x: == %b != %b", a == differs, a != differs);
    $display("mismatch after x: == %b != %b", x_first == differs_last, x_first != differs_last);
    $display("x against x: === %b !== %b", a === same, a !== same);
    $display("x against 0: === %b !== %b", a === maybe, a !== maybe);
  end
endmodule
