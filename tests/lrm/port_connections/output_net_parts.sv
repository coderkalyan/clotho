// 23.3.3.3, 6.6: ports connected to parts of a net, or driving parts of it, are
// drivers of those bits alone. Bits without a driver stay z, and a module reads
// back the part it drives.
module part(input [3:0] d, output wire [3:0] q);
  assign q = d;
  wire [3:0] inverted = ~q;
endmodule

module half #(parameter int LSB = 0) (inout wire [7:0] p, input [3:0] d);
  assign p[LSB +: 4] = d;
endmodule

module top;
  logic [3:0] d[0:2];
  wire [2:0][3:0] lo;
  wire [3:0] arr[0:2];
  wire [15:0] v;

  for (genvar i = 0; i < 3; i++) begin : g
    part e(d[i], lo[i]);
    part a(d[i], arr[i]);
    part s(d[i], v[i*4 +: 4]);
  end

  wire [7:0] w;
  half #(4) upper(w, 4'ha);
  half #(0) lower(w, 4'h5);

  initial begin
    d[0] = 4'h1;
    d[1] = 4'h2;
    d[2] = 4'h3;
    #1 $display("packed element %h,%h,%h", lo[0], lo[1], lo[2]);
    $display("unpacked element %h,%h,%h", arr[0], arr[1], arr[2]);
    $display("part-select %h", v);
    d[1] = 4'ha;
    #1 $display("packed element %h,%h,%h inside %h",
                lo[0], lo[1], lo[2], g[1].e.inverted);
    $display("unpacked element %h,%h,%h inside %h",
             arr[0], arr[1], arr[2], g[1].a.inverted);
    $display("part-select %h inside %h", v, g[1].s.inverted);
    $display("inout halves %h inside %h %h", w, upper.p, lower.p);
  end
endmodule
