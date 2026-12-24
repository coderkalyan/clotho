// 7.4.5, Table 7-1: a nonexistent enumeration element reads the value given for the
// base type, not a label.
module test;
  typedef enum {RED = 3, BLUE = 5} two_t;
  typedef enum logic [2:0] {LOW = 1, HIGH = 2} four_t;
  two_t t[];
  four_t f[];
  int i;
  initial begin
    t = new[1];
    f = new[1];
    t[0] = BLUE;
    f[0] = HIGH;
    i = 1;
    $display("%0d %b", t[i], f[i]);
  end
endmodule
