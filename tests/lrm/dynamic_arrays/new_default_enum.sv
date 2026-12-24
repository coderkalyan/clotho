// 7.5.1, Table 6-7: new enumeration elements hold the default of the base type,
// not the first label.
module test;
  typedef enum {RED = 3, BLUE = 5} two_t;
  typedef enum logic [2:0] {LOW = 1, HIGH = 2} four_t;
  two_t t[];
  four_t f[];
  initial begin
    t = new[2];
    f = new[2];
    $display("%0d", t[1]);
    $display("%b", f[1]);
  end
endmodule
