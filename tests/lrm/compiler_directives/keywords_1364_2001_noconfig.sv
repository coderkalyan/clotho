// "1364-2001-noconfig" is "1364-2001" without ten words of configurations
// (22.14.4). localparam and signed are still reserved.
`begin_keywords "1364-2001-noconfig"
module t;
  localparam N = 3;
  reg signed [3:0] r;
  integer cell, config, design, endconfig, incdir, include, instance, liblist,
          library, use;
  initial begin
    r = 4'b1111;
    cell = 1; config = 1; design = 1; endconfig = 1; incdir = 1;
    include = 1; instance = 1; liblist = 1; library = 1; use = 1;
    $display("%0d", cell + config + design + endconfig + incdir + include
                    + instance + liblist + library + use);
    $display("%0d %0d", N, r);
  end
endmodule
`end_keywords
