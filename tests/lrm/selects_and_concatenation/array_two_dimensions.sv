// 11.5.2: one address per dimension selects the word, and a further select
// then addresses the bits of that word.
module t;
  logic [7:0] twod [0:1][0:2] = '{'{8'h00, 8'h01, 8'h02}, '{8'h10, 8'h11, 8'h12}};
  int         sel = 4;
  initial begin
    $display("word %h", twod[1][2]);
    $display("part %h", twod[1][2][3:0]);
    $display("bit %b", twod[1][2][sel]);
    twod[1][0][3:0] = 4'hF;
    twod[0][1][sel] = 1'b1;
    $display("write %h %h", twod[1][0], twod[0][1]);
  end
endmodule
