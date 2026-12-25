// "1364-1995" reserves only the words of Table 22-1 (22.14.2). All of Table 22-2
// are identifiers, and so are words that later versions added.
`begin_keywords "1364-1995"
module t;
  integer automatic, cell, config, design, endconfig, endgenerate, generate,
          genvar, incdir, include, instance, liblist, library, localparam,
          noshowcancelled, pulsestyle_ondetect, pulsestyle_onevent,
          showcancelled, signed, unsigned, use;
  integer uwire, logic, checker, soft;
  initial begin
    automatic = 1; cell = 1; config = 1; design = 1; endconfig = 1;
    endgenerate = 1; generate = 1; genvar = 1; incdir = 1; include = 1;
    instance = 1; liblist = 1; library = 1; localparam = 1;
    noshowcancelled = 1; pulsestyle_ondetect = 1; pulsestyle_onevent = 1;
    showcancelled = 1; signed = 1; unsigned = 1; use = 1;
    uwire = 1; logic = 1; checker = 1; soft = 1;
    $display("%0d", automatic + cell + config + design + endconfig
                    + endgenerate + generate + genvar + incdir + include
                    + instance + liblist + library + localparam
                    + noshowcancelled + pulsestyle_ondetect + pulsestyle_onevent
                    + showcancelled + signed + unsigned + use);
    $display("%0d", uwire + logic + checker + soft);
  end
endmodule
`end_keywords
