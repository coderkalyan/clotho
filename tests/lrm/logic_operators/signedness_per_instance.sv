// 11.4.4, 11.4.10, 6.20.3: >>> and < follow the type a parameter gives the operand in
// each instance.
module leaf #(parameter type T = logic [7:0])
             (output logic [7:0] shifted, output logic negative);
  T v = 8'h90;
  assign shifted = v >>> 2;
  assign negative = v < 0;
endmodule

module t;
  logic [7:0] sshift, ushift;
  logic sneg, uneg;
  leaf #(.T(logic signed [7:0])) s (.shifted(sshift), .negative(sneg));
  leaf #(.T(logic [7:0])) u (.shifted(ushift), .negative(uneg));
  initial begin
    #1;
    $display("signed: >>> %h < %b", sshift, sneg);
    $display("unsigned: >>> %h < %b", ushift, uneg);
  end
endmodule
