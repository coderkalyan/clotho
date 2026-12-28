// 20.9: $isunknown finds a single z in a nested member of a struct that also has 2-state members.
module top;
  struct {
    bit [3:0] a;
    logic [3:0] b [2];
  } s;
  initial begin
    s.a = 4'h5;
    s.b[0] = 4'h0;
    s.b[1] = 4'hF;
    $display("known %b", $isunknown(s));
    s.b[1] = 4'b11z1;
    $display("one z %b", $isunknown(s));
  end
endmodule
