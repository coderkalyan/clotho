// 23.3.3.5: an interface array is matched to a module array from left index to left index.
interface bus;
  logic [7:0] v;
endinterface

module m(bus p);
  logic [7:0] got;
  assign got = p.v;
endmodule

module top;
  bus arr[3:0]();
  m u[0:3](.p(arr));
  initial begin
    arr[0].v = 8'd10;
    arr[1].v = 8'd11;
    arr[2].v = 8'd12;
    arr[3].v = 8'd13;
    #1 $display("%0d %0d %0d %0d", u[0].got, u[1].got, u[2].got, u[3].got);
  end
endmodule
