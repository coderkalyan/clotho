// 10.6.2: the rules hold in every part of a vector wider than a machine word.
module top;
  logic [199:0] a = 200'h5;
  logic [199:0] v = 200'h0;
  logic [199:0] d = 200'h0;
  wire [199:0] w;

  assign w = d;

  initial begin
    a[199:196] = 4'ha;
    force v = a;
    #1 $display("variable forced: %h %h %h", v[199:196], v[99:96], v[3:0]);
    a[131:128] = 4'hc;
    #1 $display("source changed above bit 128: %h", v[131:128]);
    v[99:96] = 4'hf;
    #1 $display("written above bit 64: %h", v[99:96]);
    release v;
    v[99:96] = 4'hf;
    #1 $display("released and written: %h %h", v[131:128], v[99:96]);

    force w[135:120] = 16'hbeef;
    #1 $display("net bits 135:120 forced: %h", w[139:116]);
    d = '1;
    #1 $display("driver changed: %h", w[139:116]);
    release w[135:120];
    #1 $display("net released: %h", w[139:116]);
  end
endmodule
