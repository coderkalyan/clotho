// A type name has the scope of a data name: an inner typedef hides an outer one in its block only.
module top;
  typedef bit [7:0] t;
  initial begin
    begin : inner
      typedef bit [15:0] t;
      t v;
      $display("inner %0d", $bits(v));
    end
    begin : beside
      t v;
      $display("beside %0d", $bits(v));
    end
  end
endmodule
