// "1364-2005" reserves uwire (22.14.5) but none of the words that 1800-2005
// added, Table 22-4. They are the columns of the table, one after the other.
`begin_keywords "1364-2005"
module t;
  uwire w;
  assign w = 1'b1;
  // 33 words
  integer alias = 1, always_comb = 1, always_ff = 1, always_latch = 1,
          assert = 1, assume = 1, before = 1, bind = 1, bins = 1, binsof = 1,
          bit = 1, break = 1, byte = 1, chandle = 1, class = 1, clocking = 1,
          const = 1, constraint = 1, context = 1, continue = 1, cover = 1,
          covergroup = 1, coverpoint = 1, cross = 1, dist = 1, do = 1,
          endclass = 1, endclocking = 1, endgroup = 1, endinterface = 1,
          endpackage = 1, endprogram = 1, endproperty = 1;
  // 33 words
  integer endsequence = 1, enum = 1, expect = 1, export = 1, extends = 1,
          extern = 1, final = 1, first_match = 1, foreach = 1, forkjoin = 1,
          iff = 1, ignore_bins = 1, illegal_bins = 1, import = 1, inside = 1,
          int = 1, interface = 1, intersect = 1, join_any = 1, join_none = 1,
          local = 1, logic = 1, longint = 1, matches = 1, modport = 1, new = 1,
          null = 1, package = 1, packed = 1, priority = 1, program = 1,
          property = 1, protected = 1;
  // 31 words
  integer pure = 1, rand = 1, randc = 1, randcase = 1, randsequence = 1,
          ref = 1, return = 1, sequence = 1, shortint = 1, shortreal = 1,
          solve = 1, static = 1, string = 1, struct = 1, super = 1, tagged = 1,
          this = 1, throughout = 1, timeprecision = 1, timeunit = 1, type = 1,
          typedef = 1, union = 1, unique = 1, var = 1, virtual = 1, void = 1,
          wait_order = 1, wildcard = 1, with = 1, within = 1;
  initial begin
    #1;
    $display("%b", w);
    $display("%0d", alias + always_comb + always_ff + always_latch + assert
        + assume + before + bind + bins + binsof + bit + break + byte + chandle
        + class + clocking + const + constraint + context + continue + cover
        + covergroup + coverpoint + cross + dist + do + endclass + endclocking
        + endgroup + endinterface + endpackage + endprogram + endproperty);
    $display("%0d", endsequence + enum + expect + export + extends + extern
        + final + first_match + foreach + forkjoin + iff + ignore_bins
        + illegal_bins + import + inside + int + interface + intersect
        + join_any + join_none + local + logic + longint + matches + modport
        + new + null + package + packed + priority + program + property
        + protected);
    $display("%0d", pure + rand + randc + randcase + randsequence + ref + return
        + sequence + shortint + shortreal + solve + static + string + struct
        + super + tagged + this + throughout + timeprecision + timeunit + type
        + typedef + union + unique + var + virtual + void + wait_order
        + wildcard + with + within);
  end
endmodule
`end_keywords
