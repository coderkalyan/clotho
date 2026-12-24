// 10.4, 10.4.2: an update to a bit of a member of an array element leaves the rest
// of the bits, the other member and the other element alone.
module top;
  typedef struct {
    logic [3:0] f;
    int n;
  } rec_t;

  rec_t r [0:1];

  initial begin
    r[0].f = 4'b0000;
    r[0].n = 1;
    r[1].f = 4'b0000;
    r[1].n = 2;
    r[1].f[2] <= 1'b1;
    r[0].n = 8;
    r[1].f[0] = 1'b1;
    r[1].n = 9;
    #1;
    $display("r[0] f=%b n=%0d", r[0].f, r[0].n);
    $display("r[1] f=%b n=%0d", r[1].f, r[1].n);
  end
endmodule
