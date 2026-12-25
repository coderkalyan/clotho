module test;
  typedef union soft { bit [7:0] narrow; bit [15:0] wide; } u_t;
  u_t u;

  initial begin
    u.wide = 16'habcd;
    $display("bits %0d", $bits(u_t));
    $display("narrow %h top %h", u.narrow, u[15:8]);
    u.narrow = 8'h5a;
    $display("wide %h", u.wide);
  end
endmodule
