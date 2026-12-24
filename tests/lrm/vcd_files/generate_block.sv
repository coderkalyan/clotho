`timescale 1ns/1ns

package vcd;  // reads a VCD file back as one history per variable
  string kind[string];   // variable path -> var_type and size
  string index[string];  // variable path -> index in its reference
  string code[string];   // variable path -> identifier code
  string scope[string];  // scope path -> scope_type
  bit is_event[string];  // identifier code -> whether its value means nothing
  string hist[string];   // identifier code -> its changes, as time in ns:value
  string prior[string];  // identifier code -> hist without the last time
  longint last[string];  // identifier code -> the last time in hist
  bit sections;          // whether hist names the section of a value

  function automatic string rest(int fd);  // the tokens up to $end, joined
    string tok, all;
    while ($fscanf(fd, "%s", tok) == 1 && tok != "$end") all = {all, tok};
    return all;
  endfunction

  function automatic void load(string file);
    string tok, size, id, path, name, section, val;
    longint n, fs, now = -1;
    int fd, i;
    kind.delete();
    fd = $fopen(file, "r");
    if (fd == 0) begin $display("no file %s", file); return; end
    while ($fscanf(fd, "%s", tok) == 1)
      case (tok)
        "$date", "$version", "$comment", "$enddefinitions": void'(rest(fd));
        "$timescale": begin
          val = rest(fd);
          void'($sscanf(val, "%d%s", n, id));
          fs = n * (id == "ns" ? 1000000 : id == "ps" ? 1000 : id == "fs" ? 1 : 0);
        end
        "$scope": begin
          void'($fscanf(fd, "%s", val));
          path = {path, ".", rest(fd)};
          scope[path.substr(1, path.len() - 1)] = val;
        end
        "$upscope": begin
          void'(rest(fd));
          for (i = path.len() - 1; i > 0 && path[i] != "."; i--) ;
          path = path.substr(0, i - 1);
        end
        "$var": begin
          void'($fscanf(fd, "%s%s%s", tok, size, id));
          val = rest(fd);  // the reference
          for (i = 0; i < val.len() && val[i] != "["; i++) ;
          name = {path.substr(1, path.len() - 1), ".", val.substr(0, i - 1)};
          if (kind.exists(name)) $display("%s is defined twice", name);
          is_event[id] = tok == "event";
          if (tok == "realtime") tok = "real";  // synonyms
          if (tok != "real" && tok != "event") tok = {tok, " ", size};
          kind[name] = tok;
          index[name] = val.substr(i, val.len() - 1);
          code[name] = id;
          hist[id] = "";
          prior[id] = "";
          last[id] = -2;
        end
        "$dumpvars", "$dumpall", "$dumpon", "$dumpoff": section = tok;
        "$end": section = "";
        default:
          if (tok[0] == "#") begin
            void'($sscanf(tok, "#%d", n));
            now = n * fs / 1000000;
          end else begin
            if (tok[0] inside {"b", "B", "r", "R"}) begin
              val = tok.substr(1, tok.len() - 1);
              void'($fscanf(fd, "%s", id));
            end else begin
              val = tok.substr(0, 0);
              id = tok.substr(1, tok.len() - 1);
            end
            if (!hist.exists(id)) $display("%s at %0d has no $var", val, now);
            else begin  // of several changes at one time, the last one counts
              if (is_event[id]) val = "-";
              if (last[id] != now) prior[id] = hist[id];
              hist[id] = {prior[id], $sformatf(" %0d:%s", now, val.tolower())};
              if (sections && section != "") hist[id] = {hist[id], "(", section, ")"};
              last[id] = now;
            end
          end
      endcase
    $fclose(fd);
  endfunction

  function automatic void show(string name);
    if (kind.exists(name)) $display("%s %s:%s", name, kind[name], hist[code[name]]);
    else $display("%s is not dumped", name);
  endfunction

  function automatic void show_all();
    foreach (kind[p]) show(p);
  endfunction

  function automatic void show_scope(string path);
    if (scope.exists(path)) $display("%s %s", path, scope[path]);
    else $display("%s is not a scope", path);
  endfunction
endpackage

// A generate block is a scope of type begin under its name, also in a loop, in
// another block, or without a name of its own. Each instance of the module has
// its own blocks, and the blocks may hold instances.
module leaf(input wire y);
endmodule

module mid;
  logic d = 0;
  logic w = 1;
  for (genvar i = 0; i < 2; i++) begin : lp
    logic [3:0] lv = 4 + i;
    if (1) begin : inner
      logic [3:0] iv = 8 + i;
    end
  end
  if (1) begin  // genblk2
    logic uv = 0;
    initial #3 uv = 1;
  end
  if (1) begin : g
    wire w;
    assign w = d;
    leaf u(.y(w));
  end
  logic after = 1;
endmodule

module t;
  mid m0(), m1();
  initial begin
    $dumpfile("vcd_files_generate_block.vcd");
    $dumpvars(0, t);
    #5 m0.d = 1;
    #5 m1.d = 1;
    #5 $dumpflush;
    vcd::load("vcd_files_generate_block.vcd");
    vcd::show_scope("t.m0.lp[0]");
    vcd::show_scope("t.m0.lp[1].inner");
    vcd::show_scope("t.m0.genblk2");
    vcd::show_scope("t.m0.g");
    vcd::show_scope("t.m0.g.u");
    vcd::show("t.m0.lp[0].lv");
    vcd::show("t.m0.lp[1].lv");
    vcd::show("t.m0.lp[0].inner.iv");
    vcd::show("t.m0.lp[1].inner.iv");
    vcd::show("t.m0.genblk2.uv");
    vcd::show("t.m0.w");
    vcd::show("t.m0.g.w");
    vcd::show("t.m0.g.u.y");
    vcd::show("t.m0.after");
    vcd::show("t.m1.g.w");
    vcd::show("t.m1.g.u.y");
    vcd::show("t.m1.after");
  end
endmodule
