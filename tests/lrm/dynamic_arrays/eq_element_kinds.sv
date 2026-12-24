// 11.2.2, 11.4.5: elements compare by value and with all their bits: reals as real
// numbers, wide vectors to the top bit, structures member by member.
module test;
  typedef struct {
    string s;
    logic [3:0] b;
  } rec_t;
  real ra[];
  real rb[];
  logic [99:0] wa[];
  logic [99:0] wb[];
  rec_t sa[];
  rec_t sb[];
  initial begin
    ra = new[1];
    rb = new[1];
    ra[0] = 0.0;
    rb[0] = -0.0;
    $display("real %b", ra == rb);
    wa = new[1];
    wb = new[1];
    wa[0] = 100'd5;
    wb[0] = 100'd5;
    wb[0][99] = 1'b1;
    $display("wide %b", wa == wb);
    sa = new[1];
    sb = new[1];
    sa[0].s = "ab";
    sb[0].s = "ab";
    sa[0].b = 4'd1;
    sb[0].b = 4'd1;
    $display("struct same %b", sa == sb);
    sb[0].b = 4'bxxxx;
    $display("struct unknown %b", sa == sb);
    sb[0].s = "cd";
    $display("struct different %b", sa == sb);
  end
endmodule
