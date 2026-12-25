// 6.19.4: in an expression a variable or a member has the signedness of the base type.
module top;
  enum byte             {NEG = -2} a;
  enum byte unsigned    {HIGH = 200} b;
  enum bit signed [3:0] {MINUS = -3} c;
  enum bit [3:0]        {PLUS = 13} d;
  int i;
  initial begin
    a = NEG;
    b = HIGH;
    c = MINUS;
    d = PLUS;
    i = a * 3;     $display("byte variable %0d", i);
    i = NEG * 3;   $display("byte member %0d", i);
    i = b;         $display("byte unsigned variable %0d", i);
    i = HIGH;      $display("byte unsigned member %0d", i);
    i = c;         $display("signed vector variable %0d", i);
    i = MINUS;     $display("signed vector member %0d", i);
    i = d;         $display("vector variable %0d", i);
    i = PLUS;      $display("vector member %0d", i);
  end
endmodule
