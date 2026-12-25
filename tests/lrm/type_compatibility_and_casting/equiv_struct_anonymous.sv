// Anonymous unpacked structs of two declarations differ in type even with the same members.
module top;
  struct {int A; int B;} AB1;
  struct {int A; int B;} AB3;
  initial begin
    AB3 = AB1;
    $display("done");
  end
endmodule
