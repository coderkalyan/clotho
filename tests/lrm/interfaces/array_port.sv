// 23.3.3.5: an unpacked array of interfaces connects to a port array of the same size.
interface bus;
  logic [7:0] v;
endinterface

module m(bus p[3]);
  initial begin
    #1 $display("%h %h %h", p[0].v, p[1].v, p[2].v);
    p[1].v = 8'hee;
  end
endmodule

module top;
  bus arr[4:6]();
  m u(.p(arr));
  initial begin
    arr[4].v = 8'h04;
    arr[5].v = 8'h05;
    arr[6].v = 8'h06;
    #2 $display("%h %h %h", arr[4].v, arr[5].v, arr[6].v);
  end
endmodule
