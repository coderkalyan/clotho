// A comma directly inside matched [] does not end an actual argument (22.5.1).
`define EACH(x) foreach (x)
module t;
  int m [2][3];
  int n = 0;
  initial begin
    `EACH(m[i,j]) n++;
    $display("%0d", n);
  end
endmodule
