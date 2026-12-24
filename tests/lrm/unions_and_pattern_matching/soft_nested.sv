module test;
  typedef union soft packed {
    struct packed {
      bit [4:0] valA, valB, valC;
    } D1;
    struct packed {
      bit [1:0] valX;
      union soft {
        bit [9:0] F1;
        bit [7:0] F2;
      } valY;
    } D2;
  } data_t;
  data_t u;

  initial begin
    u.D1.valA = 5'b11111;
    u.D1.valB = 5'b11000;
    u.D1.valC = 5'b11111;
    $display("bits %0d", $bits(data_t));
    $display("valX %b F1 %b F2 %b", u.D2.valX, u.D2.valY.F1, u.D2.valY.F2);
    u.D2.valY.F2 = 8'b10100101;
    $display("D1 %b %b %b", u.D1.valA, u.D1.valB, u.D1.valC);
    u.D2.valX = 2'b00;
    $display("D1 %b %b %b", u.D1.valA, u.D1.valB, u.D1.valC);
  end
endmodule
