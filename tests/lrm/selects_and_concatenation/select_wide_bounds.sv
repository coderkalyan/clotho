// 11.5.1: a wide vector is addressed by its declared bounds as a narrow one is.
// The shifts show where the bits lie without using a select.
module t;
  logic [9000:5000] c = '0;
  logic [0:8191]    d = '0;
  int               i;
  initial begin
    i = 4998;
    c[i +: 4] = 4'b0110;
    $display("offset variable %b", c[i +: 4]);
    $display("offset constant %b", c[5001:5000]);
    $display("offset place %b", 4'(c));
    i = 300;
    d[i +: 8] = 8'h1e;
    $display("ascending variable %h", d[i +: 8]);
    $display("ascending constant %h", d[300:307]);
    $display("ascending place %h", 16'(d >> 7884));
  end
endmodule
